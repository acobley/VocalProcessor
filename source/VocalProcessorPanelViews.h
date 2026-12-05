//------------------------------------------------------------------------
// VocalProcessor - the panel's views
//
// R2Synth's black-panel views (R2SynthPanelViews, the Polivoks-style
// design), carried across without the worn-panel marks:
//
//   Backdrop       everything that never changes: the ground, the header
//                  and its wordmark, the corner screws, the ten boxed
//                  sections with their titles, the chevrons and the
//                  screen's cut-out. One view, behind the rest.
//   Knob           black, knurled, a white line, a printed scale, the
//                  reading and the label underneath.
//   RotarySwitch   a chicken-head selector with its positions printed
//                  round it, the one that is set marked in red. Widened
//                  here from three positions to five.
//   Scope          a small OLED: true black, a dot grid, a green trace.
//   PresetDisplay  new: the factory preset, < name >, on an OLED in the
//                  header. Click the arrows to step, the name for a menu.
//   IrPanel        new: the speaker IR's name on a small OLED, and a LOAD
//                  button under it. A click anywhere asks for the file.
//   LogoButton     the wordmark, clickable: opens the About box.
//   AboutBox       WornVinyl's About box, over the dimmed panel.
//
// THE SAME RULES AS R2SYNTH. No bitmaps: everything is paths, the
// lettering included. And no numbers made here: every reading comes in
// through a formatter the editor hands over, which asks the controller -
// so the panel and the host cannot disagree.
//------------------------------------------------------------------------

#pragma once

#include "AboutInfo.h"
#include "SciFiLettering.h"
#include "VocalProcessorLayout.h"
#include "vstgui/vstgui.h"

#include <functional>
#include <string>
#include <vector>

namespace VocalProcessor {
namespace Panel {

namespace Palette {
const VSTGUI::CColor kGround     ( 18,  18,  18, 255);
const VSTGUI::CColor kHeader     ( 12,  12,  12, 255);
const VSTGUI::CColor kHeaderRule (233, 230, 220, 255);
const VSTGUI::CColor kSection    ( 21,  21,  21, 255);
const VSTGUI::CColor kSectionEdge(217, 214, 204, 255);
const VSTGUI::CColor kInk        (244, 241, 232, 255);
const VSTGUI::CColor kInkSoft    (185, 182, 174, 255);
const VSTGUI::CColor kInkDim     (143, 140, 133, 255);
const VSTGUI::CColor kDivider    ( 90,  88,  82, 255);
const VSTGUI::CColor kTick       (233, 230, 220, 255);
const VSTGUI::CColor kRed        (226,  52,  43, 255);
const VSTGUI::CColor kScrew      ( 58,  58,  58, 255);
const VSTGUI::CColor kKnobBody   ( 10,  10,  10, 255);
const VSTGUI::CColor kKnobRim    ( 47,  47,  47, 255);
const VSTGUI::CColor kBezel      (  5,   5,   5, 255);
const VSTGUI::CColor kBezelEdge  ( 60,  60,  60, 255);
const VSTGUI::CColor kScreen     (  0,   0,   0, 255);
const VSTGUI::CColor kGridDot    ( 42,  45,  51, 255);
const VSTGUI::CColor kScreenText (141, 150, 163, 255);
const VSTGUI::CColor kPhosphor   ( 56, 240, 160, 255);   // the screens' green
} // namespace Palette

enum class Align { Left, Centre, Right };

/** A run of lettering: its ink box vertically centred on `centreY`,
    starting at, centred on or ending at `x`. `strokeUnits` > 0 strokes
    the same glyphs at another weight - the wordmark's inline cut. */
void drawLettering (VSTGUI::CDrawContext* context, const std::string& text, const Lettering::Style& style,
                    const VSTGUI::CColor& colour, VSTGUI::CCoord x, VSTGUI::CCoord centreY,
                    Align align = Align::Left, double strokeUnits = -1.0);

std::string upper (const std::string& s);

//------------------------------------------------------------------------
class Backdrop : public VSTGUI::CView
{
public:
	explicit Backdrop (const VSTGUI::CRect& size);
	void draw (VSTGUI::CDrawContext* context) override;
	CLASS_METHODS (Backdrop, VSTGUI::CView)
};

//------------------------------------------------------------------------
/** A ROTARY KNOB. The whole rectangle, reading and label included, takes
    the drag: vertical, up increases, 200 pixels for the whole range,
    Shift ten times finer; double-click for the default; the wheel steps. */
class Knob : public VSTGUI::CControl
{
public:
	Knob (const VSTGUI::CRect& size, VSTGUI::IControlListener* listener, int32_t tag, int diameter, bool bipolar);

	void setLabel (const std::string& label) { mLabel = upper (label); }
	void setFormatter (std::function<std::string (float)> formatter) { mFormatter = std::move (formatter); }
	/** Drawn faint: the knob still works, but does nothing in this mode
	    (the modelled speaker's knobs while an IR plays). */
	void setDimmed (bool dimmed) { if (dimmed != mDimmed) { mDimmed = dimmed; invalid (); } }

	void draw (VSTGUI::CDrawContext* context) override;
	void onMouseDownEvent (VSTGUI::MouseDownEvent& event) override;
	void onMouseMoveEvent (VSTGUI::MouseMoveEvent& event) override;
	void onMouseUpEvent (VSTGUI::MouseUpEvent& event) override;
	void onMouseCancelEvent (VSTGUI::MouseCancelEvent& event) override;
	void onMouseWheelEvent (VSTGUI::MouseWheelEvent& event) override;

	CLASS_METHODS (Knob, VSTGUI::CControl)

	static double angleOf (double normalized) { return 135.0 + 270.0 * normalized; }

private:
	int mDiameter;
	bool mBipolar;
	std::string mLabel;
	std::function<std::string (float)> mFormatter;
	bool mDimmed = false;
	bool mDragging = false;
	VSTGUI::CCoord mLastY = 0.;
};

//------------------------------------------------------------------------
/** A ROTARY SELECTOR. Click a position's name (or anywhere towards it)
    for that position, the knob itself to step on; the wheel steps.
    Positions are spread evenly over 0..1, as an Enum parameter's are. */
class RotarySwitch : public VSTGUI::CControl
{
public:
	RotarySwitch (const VSTGUI::CRect& size, VSTGUI::IControlListener* listener, int32_t tag,
	              const Layout::Control& layout);

	void setNames (const std::vector<std::string>& names);
	void setLabel (const std::string& label) { mLabel = upper (label); }

	void draw (VSTGUI::CDrawContext* context) override;
	void onMouseDownEvent (VSTGUI::MouseDownEvent& event) override;
	void onMouseUpEvent (VSTGUI::MouseUpEvent& event) override;
	void onMouseWheelEvent (VSTGUI::MouseWheelEvent& event) override;

	/** The view is wider than its cell, so the position names printed
	    round it are not clipped; only the CELL takes clicks, so it never
	    steals one from the knob beside it. */
	bool hitTest (const VSTGUI::CPoint& where, const VSTGUI::Event& event = VSTGUI::noEvent ()) override;

	/** How far the view reaches past its cell on each side. */
	static constexpr VSTGUI::CCoord kOverhang = 22.;

	CLASS_METHODS (RotarySwitch, VSTGUI::CControl)

private:
	int count () const { return static_cast<int> (mNames.size ()); }
	int currentIndex () const;
	void select (int index);

	Layout::Control mLayout;
	Layout::Selector mGeometry;
	std::vector<std::string> mNames;
	std::string mLabel;
};

//------------------------------------------------------------------------
/** A SCREEN: a black OLED with a dot grid, a caption top left, a figure
    top right, a legend along the foot, one green trace with a fill. The
    trace is 0..1, y up, clamped. Mouse-disabled. */
class Scope : public VSTGUI::CView
{
public:
	explicit Scope (const VSTGUI::CRect& size);

	void setCurve (const std::vector<float>& curve) { mCurve = curve; invalid (); }
	void setCaption (const std::string& caption) { mCaption = caption; }
	void setAnnotation (const std::string& annotation) { if (annotation != mAnnotation) { mAnnotation = annotation; invalid (); } }
	void setLegend (const std::string& left, const std::string& right) { mLegendLeft = left; mLegendRight = right; }
	/** A dotted horizontal line at `fraction` of the height (0 dB). */
	void setReference (double fraction) { mReference = fraction; }

	void draw (VSTGUI::CDrawContext* context) override;
	CLASS_METHODS (Scope, VSTGUI::CView)

private:
	VSTGUI::CRect plotRect () const;

	std::vector<float> mCurve;
	std::string mCaption, mAnnotation, mLegendLeft, mLegendRight;
	double mReference = -1.0;
};

//------------------------------------------------------------------------
/** THE PRESET SELECTOR: < name > on an OLED. Its value is the program
    parameter's, normalised; the arrows step, the name opens a menu of
    every preset, and an edited knob shows as a "*" after the name. */
class PresetDisplay : public VSTGUI::CControl
{
public:
	PresetDisplay (const VSTGUI::CRect& size, VSTGUI::IControlListener* listener, int32_t tag);

	void setNames (const std::vector<std::string>& names) { mNames = names; invalid (); }
	void setModified (bool modified) { if (modified != mModified) { mModified = modified; invalid (); } }

	void draw (VSTGUI::CDrawContext* context) override;
	void onMouseDownEvent (VSTGUI::MouseDownEvent& event) override;

	CLASS_METHODS (PresetDisplay, VSTGUI::CControl)

	int currentIndex () const;

private:
	void select (int index);

	std::vector<std::string> mNames;
	bool mModified = false;
};

//------------------------------------------------------------------------
/** THE SPEAKER IR: its name, wrapped, on a small OLED ("NO IR" when none,
    the error when a file would not load), a LOAD button and the label.
    A click calls `onLoad`; the editor runs the file dialog. */
class IrPanel : public VSTGUI::CView
{
public:
	explicit IrPanel (const VSTGUI::CRect& size);

	void setName (const std::string& name) { if (name != mName) { mName = name; invalid (); } }
	void setActive (bool active) { if (active != mActive) { mActive = active; invalid (); } }
	void setOnLoad (std::function<void ()> onLoad) { mOnLoad = std::move (onLoad); }

	void draw (VSTGUI::CDrawContext* context) override;
	void onMouseDownEvent (VSTGUI::MouseDownEvent& event) override;
	CLASS_METHODS (IrPanel, VSTGUI::CView)

	/** The name broken into lines that fit `width` at the screen's size. */
	static std::vector<std::string> wrap (const std::string& name, double width, int maxLines);

private:
	std::string mName;
	bool mActive = false;   // Speaker Type is IR: the name lit, not dimmed
	std::function<void ()> mOnLoad;
};

//------------------------------------------------------------------------
/** The wordmark as a button: draws nothing (the Backdrop paints VOCAL
    PROCESSOR), shows a hand over it, and opens the About box on a click. */
class LogoButton : public VSTGUI::CView
{
public:
	LogoButton (const VSTGUI::CRect& size, std::function<void ()> onClick);
	void draw (VSTGUI::CDrawContext* context) override;
	void onMouseEnterEvent (VSTGUI::MouseEnterEvent& event) override;
	void onMouseExitEvent (VSTGUI::MouseExitEvent& event) override;
	void onMouseDownEvent (VSTGUI::MouseDownEvent& event) override;
	void onMouseUpEvent (VSTGUI::MouseUpEvent& event) override;
	CLASS_METHODS (LogoButton, VSTGUI::CView)

private:
	std::function<void ()> mOnClick;
};

//------------------------------------------------------------------------
/** THE ABOUT BOX (WornVinyl's, SpaceDub's before it). Covers the whole
    editor: dims the panel, draws a section-style box with the wordmark and
    the rows from AboutInfo.h, and swallows every mouse event so nothing
    underneath can be touched while it is up. Any click closes it (as does
    Escape - the editor's keyboard hook). Kept in the frame for the
    editor's life and shown / hidden, never removed: it closes from inside
    its own mouse handler. */
class AboutBox : public VSTGUI::CView
{
public:
	AboutBox (const VSTGUI::CRect& size, std::function<void ()> onClose);
	void setRows (std::vector<About::Row> rows);
	const std::vector<About::Row>& getRows () const { return mRows; }
	void draw (VSTGUI::CDrawContext* context) override;
	void onMouseDownEvent (VSTGUI::MouseDownEvent& event) override;
	void onMouseUpEvent (VSTGUI::MouseUpEvent& event) override;
	void onMouseMoveEvent (VSTGUI::MouseMoveEvent& event) override;
	void onMouseWheelEvent (VSTGUI::MouseWheelEvent& event) override;
	CLASS_METHODS (AboutBox, VSTGUI::CView)

private:
	std::function<void ()> mOnClose;
	std::vector<About::Row> mRows;
};

//------------------------------------------------------------------------
} // namespace Panel
} // namespace VocalProcessor
