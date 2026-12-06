//------------------------------------------------------------------------
// VocalProcessor - the panel's views (after R2Synth's black panel)
//------------------------------------------------------------------------

#include "VocalProcessorPanelViews.h"
#include "VocalProcessorPresets.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>

using namespace VSTGUI;

namespace VocalProcessor {
namespace Panel {

namespace {

constexpr double kPi = 3.14159265358979323846;

/** VSTGUI's angles: degrees, 0 at three o'clock, clockwise (y is down). */
CPoint pointAt (const CPoint& centre, double radius, double degrees)
{
	const double t = degrees * kPi / 180.0;
	return CPoint (centre.x + radius * std::cos (t), centre.y + radius * std::sin (t));
}

/** The layout's angles: degrees from twelve o'clock, clockwise. */
CPoint pointFromTop (const CPoint& centre, double radius, double degrees)
{
	return pointAt (centre, radius, degrees - 90.0);
}

CRect circleRect (const CPoint& centre, double radius)
{
	return CRect (centre.x - radius, centre.y - radius, centre.x + radius, centre.y + radius);
}

CRect toCRect (const Layout::Rect& r)
{
	return CRect (r.left, r.top, r.right, r.bottom);
}

CLineStyle roundLine ()
{
	return CLineStyle (CLineStyle::kLineCapRound, CLineStyle::kLineJoinRound);
}

void strokeLine (CDrawContext* context, const CPoint& from, const CPoint& to, const CColor& colour, CCoord width)
{
	context->setFrameColor (colour);
	context->setLineWidth (width);
	context->setLineStyle (roundLine ());
	context->drawLine (from, to);
}

void fillCircle (CDrawContext* context, const CPoint& centre, double radius, const CColor& fill)
{
	context->setFillColor (fill);
	context->drawEllipse (circleRect (centre, radius), kDrawFilled);
}

void strokeCircle (CDrawContext* context, const CPoint& centre, double radius, const CColor& colour, CCoord width)
{
	context->setFrameColor (colour);
	context->setLineWidth (width);
	context->setLineStyle (kLineSolid);
	context->drawEllipse (circleRect (centre, radius), kDrawStroked);
}

void roundRect (CDrawContext* context, const CRect& r, CCoord radius, const CColor* fill,
                const CColor* stroke = nullptr, CCoord strokeWidth = 1.)
{
	auto path = owned (context->createGraphicsPath ());
	if (!path)
		return;
	path->addRoundRect (r, radius);
	if (fill)
	{
		context->setFillColor (*fill);
		context->drawGraphicsPath (path, CDrawContext::kPathFilled);
	}
	if (stroke)
	{
		context->setFrameColor (*stroke);
		context->setLineWidth (strokeWidth);
		context->setLineStyle (kLineSolid);
		context->drawGraphicsPath (path, CDrawContext::kPathStroked);
	}
}

/** A black knob's cap: lit from the top left, near-black at the rim. */
void fillCap (CDrawContext* context, CGraphicsPath* path, const CPoint& centre, double radius)
{
	auto gradient = owned (CGradient::create (0.0, 1.0, CColor (58, 58, 58, 255), CColor (5, 5, 5, 255)));
	if (!gradient)
		return;
	gradient->addColorStop (0.6, CColor (22, 22, 22, 255));
	context->fillRadialGradient (path, *gradient, centre, radius * 1.4, CPoint (-radius * 0.25, -radius * 0.35));
}

/** The glyphs, parsed once each. */
const std::vector<Lettering::Command>& commandsOf (const Lettering::Glyph& glyph)
{
	static std::map<const char*, std::vector<Lettering::Command>> cache;
	auto it = cache.find (glyph.path);
	if (it == cache.end ())
		it = cache.emplace (glyph.path, Lettering::parse (glyph.path)).first;
	return it->second;
}

/** A chevron pointing right, or left. */
void chevron (CDrawContext* context, double x, double y, double h, bool right, const CColor& colour, CCoord width)
{
	auto path = owned (context->createGraphicsPath ());
	if (!path)
		return;
	const double d = right ? 1.0 : -1.0;
	path->beginSubpath (CPoint (x - d * h * 0.45, y - h));
	path->addLine (CPoint (x + d * h * 0.45, y));
	path->addLine (CPoint (x - d * h * 0.45, y + h));
	context->setFrameColor (colour);
	context->setLineWidth (width);
	context->setLineStyle (roundLine ());
	context->drawGraphicsPath (path, CDrawContext::kPathStroked);
}

} // anonymous namespace

//------------------------------------------------------------------------
std::string upper (const std::string& s)
{
	std::string out (s);
	for (auto& c : out)
		c = static_cast<char> (std::toupper (static_cast<unsigned char> (c)));
	return out;
}

void drawLettering (CDrawContext* context, const std::string& text, const Lettering::Style& style,
                    const CColor& colour, CCoord x, CCoord centreY, Align align, double strokeUnits)
{
	const auto placed = Lettering::layout (text, style);
	if (placed.empty ())
		return;

	const double s = style.scale ();
	const double width = Lettering::width (text, style);
	double left = x;
	if (align == Align::Centre)
		left = x - width / 2.0;
	else if (align == Align::Right)
		left = x - width;
	const double top = centreY - style.height () / 2.0;
	const double half = style.weight / 2.0;

	auto path = owned (context->createGraphicsPath ());
	if (!path)
		return;

	for (const auto& p : placed)
	{
		const double ox = left + (p.x + half) * s;
		const double oy = top + half * s;
		auto at = [&] (double gx, double gy) { return CPoint (ox + gx * s, oy + gy * s); };

		CPoint current, start;
		for (const auto& c : commandsOf (Lettering::glyphOrDot (p.code)))
		{
			switch (c.op)
			{
				case 'M':
					current = start = at (c.x, c.y);
					path->beginSubpath (current);
					break;
				case 'L':
					current = at (c.x, c.y);
					path->addLine (current);
					break;
				case 'Q':
				{
					// The quadratic as a cubic: c1 = p0 + 2/3 (q - p0),
					// c2 = p2 + 2/3 (q - p2).
					const CPoint q = at (c.x1, c.y1);
					const CPoint end = at (c.x, c.y);
					const CPoint c1 (current.x + 2.0 / 3.0 * (q.x - current.x), current.y + 2.0 / 3.0 * (q.y - current.y));
					const CPoint c2 (end.x + 2.0 / 3.0 * (q.x - end.x), end.y + 2.0 / 3.0 * (q.y - end.y));
					path->addBezierCurve (c1, c2, end);
					current = end;
					break;
				}
				case 'Z':
					path->closeSubpath ();
					current = start;
					break;
				default:
					break;
			}
		}
	}

	context->setFrameColor (colour);
	context->setLineWidth ((strokeUnits > 0.0 ? strokeUnits : style.weight) * s);
	context->setLineStyle (roundLine ());
	context->drawGraphicsPath (path, CDrawContext::kPathStroked);
}

//------------------------------------------------------------------------
// Backdrop
//------------------------------------------------------------------------
Backdrop::Backdrop (const CRect& size)
: CView (size)
{
	setMouseEnabled (false);
}

void Backdrop::draw (CDrawContext* context)
{
	using namespace Layout;
	const CRect all = getViewSize ();
	context->setDrawMode (kAntiAliasing | kNonIntegralMode);

	// ---- the ground, the header band and the white rule under it --------
	context->setFillColor (Palette::kGround);
	context->drawRect (all, kDrawFilled);
	context->setFillColor (Palette::kHeader);
	context->drawRect (CRect (all.left, all.top, all.right, all.top + kHeaderHeight), kDrawFilled);
	context->setFillColor (Palette::kHeaderRule);
	context->drawRect (CRect (all.left, kHeaderHeight - 2, all.right, kHeaderHeight), kDrawFilled);

	// ---- the corner screws ------------------------------------------------
	const CPoint screws[] = { { 7, 7 }, { all.right - 7, 7 }, { 7, all.bottom - 7 }, { all.right - 7, all.bottom - 7 } };
	for (const auto& c : screws)
	{
		fillCircle (context, c, 3.2, Palette::kScrew);
		strokeCircle (context, c, 3.2, CColor (0, 0, 0, 255), 0.6);
		strokeLine (context, CPoint (c.x - 2.2, c.y - 2.2), CPoint (c.x + 2.2, c.y + 2.2), CColor (34, 34, 34, 255), 0.8);
	}

	// ---- the wordmark: VOCAL PROCESSOR, heavy, with the inline cut --------
	const double centreY = kHeaderHeight / 2.0;
	const double second = kWordmarkLeft + Lettering::width ("VOCAL", kTextWordmark) + kWordmarkGap;
	for (int pass = 0; pass < 2; ++pass)
	{
		const CColor ink = pass ? Palette::kHeader : Palette::kInk;
		const double stroke = pass ? 0.32 : -1.0;
		drawLettering (context, "VOCAL", kTextWordmark, ink, kWordmarkLeft, centreY, Align::Left, stroke);
		drawLettering (context, "PROCESSOR", kTextWordmark, pass ? ink : Palette::kRed, second, centreY,
		               Align::Left, stroke);
	}
	const double divider = second + Lettering::width ("PROCESSOR", kTextWordmark) + 22.0;
	context->setFillColor (Palette::kDivider);
	context->drawRect (CRect (divider, 16, divider + 1, kHeaderHeight - 18), kDrawFilled);
	drawLettering (context, "VOICE THROUGH A DEVICE  /  ONE CHAIN, TWELVE BLOCKS", kTextSubtitle,
	               Palette::kInkSoft, divider + 18, centreY);
	const Rect preset = presetRect ();
	drawLettering (context, "PRESET", kTextLabel, Palette::kInk, preset.left - 12, centreY, Align::Right);

	// ---- the ten sections, boxed in white, the title in its own box -------
	for (int i = 0; i < 10; ++i)
	{
		CRect r = toCRect (sectionRect (i));
		r.inset (0.5, 0.5);
		roundRect (context, r, 2., &Palette::kSection, &Palette::kSectionEdge, 1.2);

		const Box b = titleBox (i);
		roundRect (context, CRect (b.left, b.top, b.right, b.bottom), 2., &Palette::kSection,
		           &Palette::kSectionEdge, 1.2);
		const double c = (b.top + b.bottom) / 2.0;
		drawLettering (context, kSections[i].title, kTextTitle, Palette::kInk, b.left + 9.0, c);
		if (kSections[i].subtitle[0] != '\0')
			drawLettering (context, kSections[i].subtitle, kTextSubtitle, Palette::kInkSoft, b.right + 12.0, c);

		// ---- the chevron to the next section in the row ------------------
		if (i % 5 != 4)
			chevron (context, r.right + kChevronGap / 2.0, (r.top + r.bottom) / 2.0, 10.0, true,
			         Palette::kSectionEdge, 2.2);
	}

	// ---- the screen's black cut-out ---------------------------------------
	{
		const Rect s = responseScreen ();
		CRect r (s.left - 3, s.top - 3, s.right + 3, s.bottom + 3);
		r.inset (0.5, 0.5);
		roundRect (context, r, 4., &Palette::kBezel, &Palette::kBezelEdge, 1.);
		const Rect p = presetRect ();
		CRect q (p.left - 3, p.top - 3, p.right + 3, p.bottom + 3);
		q.inset (0.5, 0.5);
		roundRect (context, q, 4., &Palette::kBezel, &Palette::kBezelEdge, 1.);
	}

	setDirty (false);
}

//------------------------------------------------------------------------
// Knob
//------------------------------------------------------------------------
namespace {
constexpr float kDragPixels = 200.f;
} // anonymous namespace

Knob::Knob (const CRect& size, IControlListener* listener, int32_t tag, int diameter, bool bipolar)
: CControl (size, listener, tag)
, mDiameter (diameter)
, mBipolar (bipolar)
{
}

void Knob::draw (CDrawContext* context)
{
	const CRect r = getViewSize ();
	context->setDrawMode (kAntiAliasing | kNonIntegralMode);
	const float alpha = context->getGlobalAlpha ();
	if (mDimmed)
		context->setGlobalAlpha (alpha * 0.3f);

	const double v = std::clamp (static_cast<double> (getValueNormalized ()), 0.0, 1.0);
	const CPoint centre (r.left + r.getWidth () / 2., r.top + 4. + mDiameter / 2.);
	const double outer = mDiameter / 2.0;
	const double body = outer - 6.0;
	const double a = angleOf (v);

	// ---- the printed scale: eleven ticks, long at the ends and the middle
	for (int i = 0; i <= 10; ++i)
	{
		const double t = 135.0 + 27.0 * i;
		const bool longTick = (i == 0 || i == 5 || i == 10);
		strokeLine (context, pointAt (centre, body + 1.5, t), pointAt (centre, outer - (longTick ? 0.0 : 1.8), t),
		            Palette::kTick, longTick ? 1.3 : 0.9);
	}
	{
		const CPoint lo = pointFromTop (centre, outer + 1.0, -138.0);
		const CPoint hi = pointFromTop (centre, outer + 1.0, 138.0);
		drawLettering (context, mBipolar ? "-" : "0", Layout::kTextTick, Palette::kTick, lo.x - 1., lo.y + 3.,
		               Align::Right);
		drawLettering (context, mBipolar ? "+" : "10", Layout::kTextTick, Palette::kTick, hi.x + 1., hi.y + 3.,
		               Align::Left);
	}

	// ---- the knurled body ---------------------------------------------------
	{
		auto rim = owned (context->createGraphicsPath ());
		if (rim)
		{
			constexpr int kTeeth = 28;
			for (int i = 0; i < kTeeth * 2; ++i)
			{
				const CPoint p = pointAt (centre, (i % 2 == 0) ? body : body - 1.4, 360.0 * i / (kTeeth * 2));
				if (i == 0)
					rim->beginSubpath (p);
				else
					rim->addLine (p);
			}
			rim->closeSubpath ();
			context->setFillColor (Palette::kKnobBody);
			context->drawGraphicsPath (rim, CDrawContext::kPathFilled);
			context->setFrameColor (Palette::kKnobRim);
			context->setLineWidth (0.6);
			context->setLineStyle (kLineSolid);
			context->drawGraphicsPath (rim, CDrawContext::kPathStroked);
		}
		auto cap = owned (context->createGraphicsPath ());
		if (cap)
		{
			cap->addEllipse (circleRect (centre, body * 0.78));
			fillCap (context, cap, centre, body * 0.78);
			context->setFrameColor (CColor (0, 0, 0, 255));
			context->setLineWidth (0.8);
			context->setLineStyle (kLineSolid);
			context->drawGraphicsPath (cap, CDrawContext::kPathStroked);
		}
	}

	// ---- the white line -------------------------------------------------------
	strokeLine (context, pointAt (centre, body * 0.15, a), pointAt (centre, body - 0.5, a), Palette::kInk, 2.0);

	// ---- the reading and the label --------------------------------------------
	const CCoord textTop = r.top + 4. + mDiameter + Layout::kKnobGap;
	if (mFormatter)
		drawLettering (context, mFormatter (getValueNormalized ()), Layout::kTextValue, Palette::kInk, centre.x,
		               textTop + Layout::kKnobValueH / 2., Align::Centre);
	if (!mLabel.empty ())
		drawLettering (context, mLabel, Layout::kTextLabel, Palette::kInk, centre.x,
		               textTop + Layout::kKnobValueH + Layout::kKnobLabelH / 2., Align::Centre);

	context->setGlobalAlpha (alpha);
	setDirty (false);
}

void Knob::onMouseDownEvent (MouseDownEvent& event)
{
	if (!event.buttonState.isLeft ())
		return;
	if (event.clickCount >= 2)
	{
		beginEdit ();
		setValue (getDefaultValue ());
		valueChanged ();
		endEdit ();
		invalid ();
		event.consumed = true;
		return;
	}
	mDragging = true;
	mLastY = event.mousePosition.y;
	beginEdit ();
	invalid ();
	event.consumed = true;
}

void Knob::onMouseMoveEvent (MouseMoveEvent& event)
{
	if (!mDragging)
		return;
	const CCoord dy = mLastY - event.mousePosition.y;
	if (std::fabs (dy) < 0.5)
		return;
	mLastY = event.mousePosition.y;
	const float scale = event.modifiers.has (ModifierKey::Shift) ? 0.1f : 1.f;
	setValueNormalized (std::clamp (getValueNormalized () + static_cast<float> (dy) / kDragPixels * scale, 0.f, 1.f));
	valueChanged ();
	invalid ();
	event.consumed = true;
}

void Knob::onMouseUpEvent (MouseUpEvent& event)
{
	if (!mDragging)
		return;
	mDragging = false;
	endEdit ();
	invalid ();
	event.consumed = true;
}

void Knob::onMouseCancelEvent (MouseCancelEvent& event)
{
	if (mDragging)
	{
		mDragging = false;
		endEdit ();
		invalid ();
	}
	event.consumed = true;
}

void Knob::onMouseWheelEvent (MouseWheelEvent& event)
{
	const float step = event.modifiers.has (ModifierKey::Shift) ? 0.001f : 0.01f;
	beginEdit ();
	setValueNormalized (std::clamp (getValueNormalized () + static_cast<float> (event.deltaY) * step, 0.f, 1.f));
	valueChanged ();
	endEdit ();
	invalid ();
	event.consumed = true;
}

//------------------------------------------------------------------------
// RotarySwitch
//------------------------------------------------------------------------
RotarySwitch::RotarySwitch (const CRect& size, IControlListener* listener, int32_t tag,
                            const Layout::Control& layout)
: CControl (size, listener, tag)
, mLayout (layout)
, mGeometry (Layout::selectorOf (layout))
{
}

void RotarySwitch::setNames (const std::vector<std::string>& names)
{
	mNames = names;
	invalid ();
}

int RotarySwitch::currentIndex () const
{
	if (count () < 2)
		return 0;
	const int i = static_cast<int> (std::floor (getValueNormalized () * (count () - 1) + 0.5f));
	return std::clamp (i, 0, count () - 1);
}

void RotarySwitch::select (int index)
{
	if (count () < 2)
		return;
	index = std::clamp (index, 0, count () - 1);
	beginEdit ();
	setValueNormalized (static_cast<float> (index) / static_cast<float> (count () - 1));
	valueChanged ();
	endEdit ();
	invalid ();
}

void RotarySwitch::draw (CDrawContext* context)
{
	context->setDrawMode (kAntiAliasing | kNonIntegralMode);

	const auto& g = mGeometry;
	const CPoint centre (g.cx, g.cy);
	const int n = std::min (count (), g.positions);
	const int current = currentIndex ();

	for (int i = 0; i < n; ++i)
	{
		const bool set = (i == current);
		const double t = g.angle[i];
		strokeLine (context, pointFromTop (centre, g.radius + 2.5, t), pointFromTop (centre, g.radius + 8.0, t),
		            set ? Palette::kRed : Palette::kTick, set ? 2.0 : 1.6);
		const std::string name = upper (mNames[static_cast<size_t> (i)]);
		const Layout::Box b = Layout::selectorLabelBox (g, i, name);
		drawLettering (context, name, Layout::kTextLabel, set ? Palette::kInk : Palette::kInkDim, b.left,
		               (b.top + b.bottom) / 2.);
	}

	// ---- the chicken head: a round hub and a beak that points ------------
	const double a = (n > 0) ? g.angle[current] : 0.0;
	fillCircle (context, centre, g.radius * 0.8, CColor (11, 11, 11, 255));
	strokeCircle (context, centre, g.radius * 0.8, CColor (68, 68, 68, 255), 0.8);

	auto beak = owned (context->createGraphicsPath ());
	if (beak)
	{
		const CPoint tip = pointFromTop (centre, g.radius + 3.0, a);
		const CPoint left = pointFromTop (centre, 8.0, a - 90.0);
		const CPoint right = pointFromTop (centre, 8.0, a + 90.0);
		const CPoint tail = pointFromTop (centre, g.radius, a + 180.0);
		beak->beginSubpath (tip);
		beak->addLine (right);
		const CPoint c1 (right.x + 2.0 / 3.0 * (tail.x - right.x), right.y + 2.0 / 3.0 * (tail.y - right.y));
		const CPoint c2 (left.x + 2.0 / 3.0 * (tail.x - left.x), left.y + 2.0 / 3.0 * (tail.y - left.y));
		beak->addBezierCurve (c1, c2, left);
		beak->closeSubpath ();
		fillCap (context, beak, centre, g.radius);
		context->setFrameColor (CColor (0, 0, 0, 255));
		context->setLineWidth (0.8);
		context->setLineStyle (roundLine ());
		context->drawGraphicsPath (beak, CDrawContext::kPathStroked);
		strokeLine (context, pointFromTop (centre, 2.0, a), tip, Palette::kInk, 1.8);
	}

	if (!mLabel.empty ())
		drawLettering (context, mLabel, Layout::kTextLabel, Palette::kInk, g.cx, g.nameCentreY, Align::Centre);

	setDirty (false);
}

void RotarySwitch::onMouseDownEvent (MouseDownEvent& event)
{
	if (!event.buttonState.isLeft () || count () < 2)
		return;
	const int picked = Layout::selectorPositionAt (mGeometry, event.mousePosition.x, event.mousePosition.y);
	select (picked >= 0 ? picked : (currentIndex () + 1) % count ());
	event.consumed = true;
}

bool RotarySwitch::hitTest (const CPoint& where, const Event&)
{
	const Layout::Rect c = Layout::controlRect (mLayout);
	return where.x >= c.left && where.x < c.right && where.y >= c.top && where.y < c.bottom;
}

void RotarySwitch::onMouseUpEvent (MouseUpEvent& event)
{
	event.consumed = true;
}

void RotarySwitch::onMouseWheelEvent (MouseWheelEvent& event)
{
	if (event.deltaY > 0.)
		select (currentIndex () + 1);
	else if (event.deltaY < 0.)
		select (currentIndex () - 1);
	event.consumed = true;
}

//------------------------------------------------------------------------
// Scope
//------------------------------------------------------------------------
namespace {
constexpr CCoord kScopeInset = 6.;
constexpr CCoord kScopeTextH = 13.;
constexpr CCoord kScopeGrid = 24.;
constexpr CCoord kScopeDot = 12.;
} // anonymous namespace

Scope::Scope (const CRect& size)
: CView (size)
{
	setMouseEnabled (false);
}

CRect Scope::plotRect () const
{
	CRect p = getViewSize ();
	p.inset (kScopeInset, kScopeInset);
	p.top += kScopeTextH;
	p.bottom -= kScopeTextH;
	return p;
}

void Scope::draw (CDrawContext* context)
{
	using namespace Layout;
	const CRect r = getViewSize ();
	context->setDrawMode (kAntiAliasing | kNonIntegralMode);

	roundRect (context, r, 2., &Palette::kScreen);
	ConcatClip clip (*context, r);

	context->setFillColor (Palette::kGridDot);
	for (CCoord x = r.left + kScopeGrid; x < r.right - 1; x += kScopeGrid)
		for (CCoord y = r.top + kScopeDot; y < r.bottom - 1; y += kScopeDot)
			context->drawEllipse (circleRect (CPoint (x, y), 0.6), kDrawFilled);
	for (CCoord y = r.top + kScopeGrid; y < r.bottom - 1; y += kScopeGrid)
		for (CCoord x = r.left + kScopeDot; x < r.right - 1; x += kScopeDot)
			context->drawEllipse (circleRect (CPoint (x, y), 0.6), kDrawFilled);

	const double headY = r.top + 10.;
	if (!mCaption.empty ())
		drawLettering (context, mCaption, kTextScreen, Palette::kScreenText, r.left + 8., headY);
	if (!mAnnotation.empty ())
		drawLettering (context, mAnnotation, kTextScreen, Palette::kPhosphor, r.right - 8., headY, Align::Right);
	const double footY = r.bottom - 9.;
	if (!mLegendLeft.empty ())
		drawLettering (context, mLegendLeft, kTextScreen, Palette::kPhosphor, r.left + 8., footY);
	if (!mLegendRight.empty ())
		drawLettering (context, mLegendRight, kTextScreen, Palette::kPhosphor, r.right - 8., footY, Align::Right);

	const CRect p = plotRect ();
	if (mReference >= 0.0 && mReference <= 1.0)
	{
		const CCoord y = p.bottom - mReference * p.getHeight ();
		const CCoord dashes[] = { 3., 3. };
		context->setFrameColor (Palette::kScreenText);
		context->setLineWidth (1.);
		context->setLineStyle (CLineStyle (CLineStyle::kLineCapButt, CLineStyle::kLineJoinMiter, 0., 2, dashes));
		context->drawLine (CPoint (p.left, y), CPoint (p.right, y));
	}

	if (mCurve.size () >= 2)
	{
		auto pointAtIndex = [&] (size_t i) {
			double v = std::isfinite (mCurve[i]) ? static_cast<double> (mCurve[i]) : 0.0;
			v = std::clamp (v, 0.0, 1.0);
			const double x = p.left + p.getWidth () * static_cast<double> (i) / static_cast<double> (mCurve.size () - 1);
			return CPoint (x, p.bottom - v * p.getHeight ());
		};
		auto path = owned (context->createGraphicsPath ());
		auto area = owned (context->createGraphicsPath ());
		const CColor& colour = Palette::kPhosphor;
		auto gradient = owned (CGradient::create (0.0, 1.0, CColor (colour.red, colour.green, colour.blue, 97),
		                                          CColor (colour.red, colour.green, colour.blue, 5)));
		if (path && area && gradient)
		{
			path->beginSubpath (pointAtIndex (0));
			area->beginSubpath (CPoint (p.left, p.bottom));
			for (size_t i = 0; i < mCurve.size (); ++i)
			{
				if (i > 0)
					path->addLine (pointAtIndex (i));
				area->addLine (pointAtIndex (i));
			}
			area->addLine (CPoint (p.right, p.bottom));
			area->closeSubpath ();
			context->fillLinearGradient (area, *gradient, CPoint (p.left, p.top), CPoint (p.left, p.bottom));

			context->setLineStyle (roundLine ());
			CColor glow (colour);
			glow.alpha = 60;
			context->setFrameColor (glow);
			context->setLineWidth (4.1);
			context->drawGraphicsPath (path, CDrawContext::kPathStroked);
			context->setFrameColor (colour);
			context->setLineWidth (1.6);
			context->drawGraphicsPath (path, CDrawContext::kPathStroked);
		}
	}

	// The glass: a faint sheen at the top left, a hairline highlight.
	auto sheen = owned (context->createGraphicsPath ());
	auto gradient = owned (CGradient::create (0.0, 0.46, CColor (255, 255, 255, 18), CColor (255, 255, 255, 0)));
	if (sheen && gradient)
	{
		gradient->addColorStop (0.45, CColor (255, 255, 255, 4));
		sheen->addRect (r);
		context->fillLinearGradient (sheen, *gradient, CPoint (r.left, r.top), CPoint (r.left + 0.35 * r.getWidth (), r.bottom));
	}
	strokeLine (context, CPoint (r.left + 3., r.top + 0.8), CPoint (r.right - 3., r.top + 0.8), CColor (255, 255, 255, 30), 0.6);

	setDirty (false);
}

//------------------------------------------------------------------------
// PresetDisplay
//------------------------------------------------------------------------
namespace {
constexpr CCoord kArrowZone = 28.;
} // anonymous namespace

PresetDisplay::PresetDisplay (const CRect& size, IControlListener* listener, int32_t tag)
: CControl (size, listener, tag)
{
}

int PresetDisplay::currentIndex () const
{
	return presetIndexFromNormalized (getValueNormalized ());
}

void PresetDisplay::select (int index)
{
	const int n = static_cast<int> (mNames.size ());
	if (n < 1)
		return;
	index = (index % n + n) % n;
	beginEdit ();
	setValueNormalized (static_cast<float> (presetNormalizedFromIndex (index)));
	valueChanged ();
	endEdit ();
	mModified = false;
	invalid ();
}

void PresetDisplay::draw (CDrawContext* context)
{
	const CRect r = getViewSize ();
	context->setDrawMode (kAntiAliasing | kNonIntegralMode);
	roundRect (context, r, 2., &Palette::kScreen);

	const double cy = (r.top + r.bottom) / 2.0;
	chevron (context, r.left + kArrowZone / 2., cy, 6.0, false, Palette::kPhosphor, 1.8);
	chevron (context, r.right - kArrowZone / 2., cy, 6.0, true, Palette::kPhosphor, 1.8);

	const int i = currentIndex ();
	std::string name = (i >= 0 && i < static_cast<int> (mNames.size ())) ? mNames[static_cast<size_t> (i)] : "";
	if (mModified)
		name += " *";
	char number[8];
	std::snprintf (number, sizeof number, "%02d", i + 1);
	drawLettering (context, number, Layout::kTextScreen, Palette::kScreenText, r.left + kArrowZone + 4., cy);
	drawLettering (context, upper (name), Layout::kTextPreset, Palette::kPhosphor, (r.left + r.right) / 2. + 8., cy,
	               Align::Centre);
	setDirty (false);
}

void PresetDisplay::onMouseDownEvent (MouseDownEvent& event)
{
	if (!event.buttonState.isLeft ())
		return;
	const CRect r = getViewSize ();
	const double x = event.mousePosition.x;
	if (x < r.left + kArrowZone)
		select (currentIndex () - 1);
	else if (x > r.right - kArrowZone)
		select (currentIndex () + 1);
	else if (getFrame () != nullptr)
	{
		// The whole list, as a pop-up menu under the name.
		auto* menu = new COptionMenu (r, nullptr, -1);
		for (const auto& n : mNames)
			menu->addEntry (n.c_str ());
		menu->setValue (static_cast<float> (currentIndex ()));
		SharedPointer<PresetDisplay> self (this);
		menu->popup (getFrame (), CPoint (r.left, r.bottom), [self] (COptionMenu* m) {
			self->select (m->getLastResult ());
		});
		menu->forget ();
	}
	event.consumed = true;
}

//------------------------------------------------------------------------
// IrPanel
//------------------------------------------------------------------------
namespace {
constexpr CCoord kIrButtonH = 20.;
constexpr CCoord kIrGap = 8.;
} // namespace

IrPanel::IrPanel (const CRect& size)
: CView (size)
{
}

std::vector<std::string> IrPanel::wrap (const std::string& name, double width, int maxLines)
{
	std::vector<std::string> lines;
	std::string line, word;
	const auto fits = [width] (const std::string& s) { return Lettering::width (s, Layout::kTextScreen) <= width; };
	const auto flushWord = [&] () {
		if (word.empty ())
			return;
		const std::string joined = line.empty () ? word : line + " " + word;
		if (fits (joined))
			line = joined;
		else
		{
			if (! line.empty ())
				lines.push_back (line);
			// A word wider than the screen is cut across lines.
			line.clear ();
			for (char ch : word)
			{
				if (! line.empty () && ! fits (line + ch))
				{
					lines.push_back (line);
					line.clear ();
				}
				line += ch;
			}
		}
		word.clear ();
	};
	for (char ch : name)
	{
		if (ch == ' ')
			flushWord ();
		else
			word += ch;
	}
	flushWord ();
	if (! line.empty ())
		lines.push_back (line);
	if (static_cast<int> (lines.size ()) > maxLines)
	{
		lines.resize (static_cast<std::size_t> (maxLines));
		std::string& last = lines.back ();
		while (! last.empty () && ! fits (last + ".."))
			last.pop_back ();
		last += "..";
	}
	return lines;
}

void IrPanel::draw (CDrawContext* context)
{
	const CRect r = getViewSize ();
	context->setDrawMode (kAntiAliasing | kNonIntegralMode);

	// The label under it all, as a knob's.
	const CCoord labelY = r.bottom - Layout::kKnobLabelH / 2.;
	drawLettering (context, "IR FILE", Layout::kTextLabel, Palette::kInk, (r.left + r.right) / 2., labelY, Align::Centre);

	// The LOAD button.
	const CRect button (r.left + 6., labelY - Layout::kKnobLabelH / 2. - 4. - kIrButtonH, r.right - 6.,
	                    labelY - Layout::kKnobLabelH / 2. - 4.);
	roundRect (context, button, 3., &Palette::kKnobBody, &Palette::kKnobRim, 1.5);
	drawLettering (context, "LOAD", Layout::kTextLabel, Palette::kInk, (button.left + button.right) / 2.,
	               (button.top + button.bottom) / 2., Align::Centre);

	// The screen.
	const CRect screen (r.left, r.top, r.right, button.top - kIrGap);
	roundRect (context, screen, 2., &Palette::kScreen, &Palette::kBezelEdge, 1.);
	drawLettering (context, "SPEAKER IR", Layout::kTextScreen, Palette::kScreenText, (screen.left + screen.right) / 2.,
	               screen.top + 10., Align::Centre);
	const std::string text = mName.empty () ? "NO IR" : mName;
	const double lineH = Layout::kTextScreen.height () + 5.;
	const int maxLines = std::max (1, static_cast<int> ((screen.getHeight () - 24.) / lineH));
	const auto lines = wrap (upper (text), screen.getWidth () - 8., maxLines);
	const CColor& ink = (mActive && ! mName.empty ()) ? Palette::kPhosphor : Palette::kScreenText;
	double y = (screen.top + 20. + screen.bottom) / 2. - (lines.size () - 1) * lineH / 2.;
	for (const auto& l : lines)
	{
		drawLettering (context, l, Layout::kTextScreen, ink, (screen.left + screen.right) / 2., y, Align::Centre);
		y += lineH;
	}
	setDirty (false);
}

void IrPanel::onMouseDownEvent (MouseDownEvent& event)
{
	if (! event.buttonState.isLeft ())
		return;
	if (mOnLoad)
		mOnLoad ();
	event.consumed = true;
}

//------------------------------------------------------------------------
// LogoButton
//------------------------------------------------------------------------
LogoButton::LogoButton (const CRect& size, std::function<void ()> onClick)
: CView (size)
, mOnClick (std::move (onClick))
{
	setMouseEnabled (true);
	setTransparency (true);
}

void LogoButton::draw (CDrawContext*)
{
	setDirty (false);   // the Backdrop paints the wordmark
}

void LogoButton::onMouseEnterEvent (MouseEnterEvent& event)
{
	if (auto* frame = getFrame ())
		frame->setCursor (kCursorHand);
	event.consumed = true;
}

void LogoButton::onMouseExitEvent (MouseExitEvent& event)
{
	if (auto* frame = getFrame ())
		frame->setCursor (kCursorDefault);
	event.consumed = true;
}

void LogoButton::onMouseDownEvent (MouseDownEvent& event)
{
	if (event.buttonState.isLeft ())
	{
		if (auto* frame = getFrame ())
			frame->setCursor (kCursorDefault);   // the box covers us now
		if (mOnClick)
			mOnClick ();
	}
	event.consumed = true;
}

void LogoButton::onMouseUpEvent (MouseUpEvent& event)
{
	event.consumed = true;
}

//------------------------------------------------------------------------
// AboutBox
//------------------------------------------------------------------------
AboutBox::AboutBox (const CRect& size, std::function<void ()> onClose)
: CView (size)
, mOnClose (std::move (onClose))
{
	setMouseEnabled (true);
	setTransparency (true);
}

void AboutBox::setRows (std::vector<About::Row> rows)
{
	mRows = std::move (rows);
	invalid ();
}

void AboutBox::draw (CDrawContext* context)
{
	using namespace Layout;
	context->setDrawMode (kAntiAliasing | kNonIntegralMode);

	// the panel, dimmed
	context->setFillColor (CColor (0, 0, 0, 178));
	context->drawRect (getViewSize (), kDrawFilled);

	// the box: a section, with a header band like the panel's own
	const CRect box (kAboutBox.left, kAboutBox.top, kAboutBox.right, kAboutBox.bottom);
	roundRect (context, box, 2., &Palette::kSection, &Palette::kSectionEdge, 1.2);
	{
		CRect band (box.left + 1.2, box.top + 1.2, box.right - 1.2, box.top + 62.0);
		context->setFillColor (Palette::kHeader);
		context->drawRect (band, kDrawFilled);
		context->setFillColor (Palette::kHeaderRule);
		context->drawRect (CRect (band.left, band.bottom, band.right, band.bottom + 2.0), kDrawFilled);
	}

	// the wordmark, centred, drawn as the header draws it (PROCESSOR red)
	{
		const double w = Lettering::width ("VOCAL", kTextWordmark) + kWordmarkGap
		                 + Lettering::width ("PROCESSOR", kTextWordmark);
		const double left = (box.left + box.right) / 2.0 - w / 2.0;
		const double second = left + Lettering::width ("VOCAL", kTextWordmark) + kWordmarkGap;
		for (int pass = 0; pass < 2; ++pass)
		{
			const CColor ink = pass ? Palette::kHeader : Palette::kInk;
			const double stroke = pass ? 0.32 : -1.0;
			drawLettering (context, "VOCAL", kTextWordmark, ink, left, kAboutWordmarkY, Align::Left, stroke);
			drawLettering (context, "PROCESSOR", kTextWordmark, pass ? ink : Palette::kRed, second,
			               kAboutWordmarkY, Align::Left, stroke);
		}
	}
	drawLettering (context, kAboutTagline, kTextAboutValue, Palette::kInkSoft, (box.left + box.right) / 2.0,
	               kAboutTaglineY, Align::Centre);

	// the rows
	for (size_t i = 0; i < mRows.size (); ++i)
	{
		const double y = About::rowCentreY (mRows, i);
		drawLettering (context, mRows[i].label, kTextAboutLabel, Palette::kInkDim, kAboutLabelX, y);
		for (size_t l = 0; l < mRows[i].lines.size (); ++l)
			drawLettering (context, mRows[i].lines[l], kTextAboutValue, Palette::kInk, kAboutValueX,
			               y + kAboutLineGap * static_cast<double> (l));
	}

	// the way out
	context->setFillColor (Palette::kDivider);
	context->drawRect (CRect (box.left + 24.0, kAboutFooterY - 16.0, box.right - 24.0, kAboutFooterY - 15.0),
	                   kDrawFilled);
	drawLettering (context, kAboutFooter, kTextAboutNote, Palette::kInkDim, (box.left + box.right) / 2.0,
	               kAboutFooterY, Align::Centre);
	setDirty (false);
}

void AboutBox::onMouseDownEvent (MouseDownEvent& event)
{
	event.consumed = true;
	if (mOnClose)
		mOnClose ();
}

void AboutBox::onMouseUpEvent (MouseUpEvent& event)       { event.consumed = true; }
void AboutBox::onMouseMoveEvent (MouseMoveEvent& event)   { event.consumed = true; }
void AboutBox::onMouseWheelEvent (MouseWheelEvent& event) { event.consumed = true; }

//------------------------------------------------------------------------
} // namespace Panel
} // namespace VocalProcessor
