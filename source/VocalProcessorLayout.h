//------------------------------------------------------------------------
// VocalProcessor - the panel's layout, as data
//
// THE BLACK PANEL, after R2Synth's Polivoks-style design
// (R2Synth-VSTi/Designs/R2Synth-Polivoks-1b-SciFiLettering.png): matte
// black, white printing, boxed sections with their titles in their own
// boxes, black knurled knobs with printed scales, chicken-head rotary
// selectors, a small OLED screen, chevrons showing which way the signal
// goes, and every letter in Andy's 70s sci-fi lettering.
//
// The ten sections are the chain in its own order, in two rows:
//
//   PRE-FILTER > LEVELLER > DRIVE > MODULATOR > CODEC
//   TRANSMISSION > NOISE + SQUELCH > SPEAKER > SPACE > OUTPUT
//
// THE LAYOUT IS DATA, in a header with NO VSTGUI, so the editor builds
// from it and tests/LayoutTests.cpp checks it: every control inside its
// section, nothing overlapping, every label fitting its cell.
//
// A section is a grid of CELLS, kCellW x kCellH. A knob fills one cell; a
// selector with more than two positions, or long position names, spans
// two, because its names are printed round it.
//------------------------------------------------------------------------

#pragma once

#include "SciFiLettering.h"
#include "VocalProcessorParams.h"

#include <cmath>
#include <string>

namespace VocalProcessor {
namespace Layout {

struct Rect
{
	int left, top, right, bottom;
	constexpr int width () const { return right - left; }
	constexpr int height () const { return bottom - top; }
};

struct Box
{
	double left, top, right, bottom;
};

//------------------------------------------------------------------------
// The panel
//------------------------------------------------------------------------
constexpr int kCellW = 70;
constexpr int kCellH = 86;
constexpr int kMargin = 16;
constexpr int kHeaderHeight = 62;
constexpr int kSectionPadX = 14;
constexpr int kSectionTitleBand = 42;   // title box and the gap under it
constexpr int kSectionPadBottom = 8;
constexpr int kChevronGap = 26;         // between two sections in a row
constexpr int kRowGap = 14;
constexpr int kRows = 3;                // cell rows in every section

constexpr int kSectionHeight = kSectionTitleBand + kRows * kCellH + kSectionPadBottom;
constexpr int kRowTop[2] = { kHeaderHeight + 12, kHeaderHeight + 12 + kSectionHeight + kRowGap };

/** Columns per section, in panel order. Both rows add up to 17: the
    SPEAKER grew a fourth column for its impulse response, and the
    PRE-FILTER a sixth, which widens the response screen. */
constexpr int kSectionCols[10] = { 6, 2, 3, 3, 3, 3, 6, 4, 2, 2 };

constexpr int rowWidth (int firstSection)
{
	int w = 0;
	for (int i = firstSection; i < firstSection + 5; ++i)
		w += kSectionCols[i] * kCellW + 2 * kSectionPadX;
	return w + 4 * kChevronGap;
}

constexpr int kEditorWidth = 2 * kMargin + rowWidth (0);
constexpr int kEditorHeight = kRowTop[1] + kSectionHeight + kMargin;

//------------------------------------------------------------------------
// The lettering, at the panel's sizes - R2Synth's.
//------------------------------------------------------------------------
constexpr Lettering::Style kTextWordmark { 22.0, 1.7, 1.2 };
constexpr Lettering::Style kTextTitle    { 8.3, Lettering::kBold };
constexpr Lettering::Style kTextSubtitle { 5.8, Lettering::kRegular };
constexpr Lettering::Style kTextLabel    { 6.1, Lettering::kBold };
constexpr Lettering::Style kTextValue    { 6.4, Lettering::kRegular };
constexpr Lettering::Style kTextTick     { 4.8, Lettering::kRegular };
constexpr Lettering::Style kTextScreen   { 6.1, Lettering::kRegular };
constexpr Lettering::Style kTextPreset   { 8.0, Lettering::kBold };

/** Under every knob: two pixels, the reading, the label. */
constexpr int kKnobDiameter = 42;
constexpr int kKnobGap = 2;
constexpr int kKnobValueH = 13;
constexpr int kKnobLabelH = 12;

/** A selector: a band for its position names, the knob, its name. */
constexpr int kSelectorTopBand = 28;
constexpr int kSelectorDiameter = 28;
constexpr int kSelectorNameH = 12;

//------------------------------------------------------------------------
// Sections
//------------------------------------------------------------------------
struct Section
{
	const char* title;
	const char* subtitle;
	int index;   // 0..9, panel order
};

constexpr Section kSections[10] = {
	{ "PRE-FILTER",      "INPUT  BAND  HONK", 0 },
	{ "LEVELLER",        "",                  1 },
	{ "DRIVE",           "SHAPER",            2 },
	{ "MODULATOR",       "AM  RING  SHIFT",   3 },
	{ "CODEC",           "VOCODER",           4 },
	{ "TRANSMISSION",    "",                  5 },
	{ "NOISE + SQUELCH", "ADDED BEFORE THE SPEAKER", 6 },
	{ "SPEAKER",         "",                  7 },
	{ "SPACE",           "",                  8 },
	{ "OUTPUT",          "",                  9 },
};

inline Rect sectionRect (int index)
{
	const int row = index / 5;
	int x = kMargin;
	for (int i = row * 5; i < index; ++i)
		x += kSectionCols[i] * kCellW + 2 * kSectionPadX + kChevronGap;
	return { x, kRowTop[row], x + kSectionCols[index] * kCellW + 2 * kSectionPadX, kRowTop[row] + kSectionHeight };
}

/** The title's own box, top left of the section. */
inline Box titleBox (int index)
{
	const Rect s = sectionRect (index);
	const double w = Lettering::width (kSections[index].title, kTextTitle) + 18.0;
	return { s.left + 12.0, s.top + 10.0, s.left + 12.0 + w, s.top + 30.0 };
}

/** The top left of cell (col, row) in a section. */
inline Rect cellRect (int section, int col, int row, int span = 1)
{
	const Rect s = sectionRect (section);
	const int x = s.left + kSectionPadX + col * kCellW;
	const int y = s.top + kSectionTitleBand + row * kCellH;
	return { x, y, x + span * kCellW, y + kCellH };
}

//------------------------------------------------------------------------
// Controls
//------------------------------------------------------------------------
enum class Kind { Knob, Selector };

struct Control
{
	ParamID id;
	const char* label;     // short, for the panel - the host keeps the long title
	int section, col, row, span;
	Kind kind;
	bool bipolar;
	/** A selector's position names, short (nullptr = the table's). */
	const char* const* names;
	/** Pixels to move a selector's pivot sideways, so names printed round
	    it stay inside its section. */
	int nudge = 0;
};

namespace Names {
constexpr const char* kSlopes[]  = { "6", "12", "24", "48" };
constexpr const char* kCurves[]  = { "SOFT", "TUBE", "HARD", "FOLD", "RECT" };
constexpr const char* kFill[]    = { "OFF", "NOISE", "HOLD" };
constexpr const char* kMains[]   = { "50", "60" };
constexpr const char* kWhen[]    = { "END", "BOTH" };
constexpr const char* kMode[]    = { "LPC", "ROBOT" };
constexpr const char* kBypass[]  = { "IN", "OUT" };
constexpr const char* kSpeakerType[] = { "MODEL", "IR" };
} // namespace Names

constexpr Kind K = Kind::Knob;
constexpr Kind S = Kind::Selector;

/** The PRE-FILTER's top row is its screen; its controls start at row 1. */
constexpr Control kControls[] = {
	// PRE-FILTER (5 columns; the screen across row 0)
	{ kInputGain,       "INPUT",     0, 0, 1, 1, K, true,  nullptr },
	{ kLowCut,          "LOW CUT",   0, 1, 1, 1, K, false, nullptr },
	{ kLowCutSlope,     "SLOPE",     0, 2, 1, 1, S, false, Names::kSlopes },
	{ kHighCut,         "HIGH CUT",  0, 3, 1, 1, K, false, nullptr },
	{ kHighCutSlope,    "SLOPE",     0, 4, 1, 1, S, false, Names::kSlopes },
	{ kCornerResonance, "RESONANCE", 0, 0, 2, 1, K, false, nullptr },
	{ kHonkFreq,        "HONK FREQ", 0, 1, 2, 1, K, false, nullptr },
	{ kHonkGain,        "HONK",      0, 2, 2, 1, K, true,  nullptr },
	{ kHonkQ,           "HONK Q",    0, 3, 2, 1, K, false, nullptr },

	// LEVELLER
	{ kThreshold,       "THRESHOLD", 1, 0, 0, 1, K, false, nullptr },
	{ kRatio,           "RATIO",     1, 1, 0, 1, K, false, nullptr },
	{ kAttack,          "ATTACK",    1, 0, 1, 1, K, false, nullptr },
	{ kRelease,         "RELEASE",   1, 1, 1, 1, K, false, nullptr },

	// DRIVE
	{ kCurve,           "CURVE",     2, 0, 0, 2, S, false, Names::kCurves },
	{ kDrive,           "DRIVE",     2, 2, 0, 1, K, false, nullptr },
	{ kBias,            "BIAS",      2, 0, 1, 1, K, true,  nullptr },
	{ kDriveSag,        "SAG",       2, 1, 1, 1, K, false, nullptr },
	{ kDriveTilt,       "TILT",      2, 2, 1, 1, K, true,  nullptr },

	// MODULATOR
	{ kCarrierFreq,     "CARRIER",   3, 0, 0, 1, K, false, nullptr },
	{ kModDepth,        "DEPTH",     3, 1, 0, 1, K, false, nullptr },
	{ kAmRing,          "AM - RING", 3, 2, 0, 1, K, false, nullptr },
	{ kCarrierShape,    "SHAPE",     3, 0, 1, 1, K, false, nullptr },
	{ kFreqShift,       "SHIFT",     3, 1, 1, 1, K, true,  nullptr },

	// CODEC
	{ kCodecRate,       "RATE",      4, 0, 0, 1, K, false, nullptr },
	{ kAntiAlias,       "ANTI-ALIAS",4, 1, 0, 1, K, false, nullptr },
	{ kBits,            "BITS",      4, 2, 0, 1, K, false, nullptr },
	{ kCompanding,      "COMPAND",   4, 0, 1, 1, K, false, nullptr },
	{ kVocoderAmount,   "VOCODER",   4, 1, 1, 1, K, false, nullptr },
	{ kVocoderMode,     "MODE",      4, 2, 1, 1, S, false, Names::kMode, -12 },
	{ kVocoderFrame,    "FRAME",     4, 0, 2, 1, K, false, nullptr },
	{ kVocoderOrder,    "ORDER",     4, 1, 2, 1, K, false, nullptr },
	{ kRobotPitch,      "ROBOT",     4, 2, 2, 1, K, false, nullptr },

	// TRANSMISSION
	{ kFadeDepth,       "FADE",      5, 0, 0, 1, K, false, nullptr },
	{ kFadeRate,        "FADE RATE", 5, 1, 0, 1, K, false, nullptr },
	{ kFadeSelectivity, "SWIRL",     5, 2, 0, 1, K, false, nullptr },
	{ kWobbleDepth,     "WOBBLE",    5, 0, 1, 1, K, false, nullptr },
	{ kWobbleRate,      "WOB RATE",  5, 1, 1, 1, K, false, nullptr },
	{ kDropouts,        "DROPOUTS",  5, 2, 1, 1, K, false, nullptr },
	{ kDropoutLength,   "LENGTH",    5, 0, 2, 1, K, false, nullptr },
	{ kDropoutFill,     "FILL",      5, 1, 2, 2, S, false, Names::kFill },

	// NOISE + SQUELCH
	{ kHissLevel,       "HISS",      6, 0, 0, 1, K, false, nullptr },
	{ kHissColour,      "COLOUR",    6, 1, 0, 1, K, true,  nullptr },
	{ kHumLevel,        "HUM",       6, 2, 0, 1, K, false, nullptr },
	{ kHumMains,        "MAINS",     6, 3, 0, 1, S, false, Names::kMains },
	{ kHumBuzz,         "BUZZ",      6, 4, 0, 1, K, false, nullptr },
	{ kNoiseFollow,     "FOLLOW",    6, 5, 0, 1, K, true,  nullptr },
	{ kCrackleDensity,  "CRACKLE",   6, 0, 1, 1, K, false, nullptr },
	{ kCrackleLevel,    "CRK LEVEL", 6, 1, 1, 1, K, false, nullptr },
	{ kWhistleLevel,    "WHISTLE",   6, 2, 1, 1, K, false, nullptr },
	{ kWhistleFreq,     "WHS FREQ",  6, 3, 1, 1, K, false, nullptr },
	{ kWhistleDrift,    "DRIFT",     6, 4, 1, 1, K, false, nullptr },
	{ kWhistleKeying,   "KEYING",    6, 5, 1, 1, K, false, nullptr },
	{ kSquelchTail,     "TAIL",      6, 0, 2, 1, K, false, nullptr },
	{ kTailLevel,       "TAIL LVL",  6, 1, 2, 1, K, false, nullptr },
	{ kBeepLevel,       "BEEP",      6, 2, 2, 1, K, false, nullptr },
	{ kBeepPitch,       "BEEP PITCH",6, 3, 2, 1, K, false, nullptr },
	{ kBeepWhen,        "WHEN",      6, 4, 2, 2, S, false, Names::kWhen },

	// SPEAKER
	{ kSpeakerAmount,   "AMOUNT",    7, 0, 0, 1, K, false, nullptr },
	{ kSpeakerSize,     "SIZE",      7, 1, 0, 1, K, false, nullptr },
	{ kSpeakerBox,      "BOX",       7, 2, 0, 1, K, false, nullptr },
	{ kSpeakerModes,    "MODES",     7, 0, 1, 1, K, false, nullptr },
	{ kHornLength,      "HORN",      7, 1, 1, 1, K, false, nullptr },
	{ kHornFeedback,    "HORN FB",   7, 2, 1, 1, K, false, nullptr },
	{ kRattle,          "RATTLE",    7, 0, 2, 1, K, false, nullptr },
	{ kHowl,            "HOWL",      7, 1, 2, 1, K, false, nullptr },
	{ kHowlPitch,       "HOWL PITCH",7, 2, 2, 1, K, false, nullptr },
	{ kSpeakerType,     "TYPE",      7, 3, 0, 1, S, false, Names::kSpeakerType, 10 },

	// SPACE (with the post-filter, which sits just before it)
	{ kPostLowCut,      "POST LO",   8, 0, 0, 1, K, false, nullptr },
	{ kPostHighCut,     "POST HI",   8, 1, 0, 1, K, false, nullptr },
	{ kEchoTime,        "ECHO",      8, 0, 1, 1, K, false, nullptr },
	{ kEchoFeedback,    "FEEDBACK",  8, 1, 1, 1, K, false, nullptr },
	{ kEchoLevel,       "ECHO LVL",  8, 0, 2, 1, K, false, nullptr },
	{ kRoom,            "ROOM",      8, 1, 2, 1, K, false, nullptr },

	// OUTPUT
	{ kWidth,           "WIDTH",     9, 0, 0, 1, K, false, nullptr },
	{ kMix,             "MIX",       9, 1, 0, 1, K, false, nullptr },
	{ kOutputTrim,      "TRIM",      9, 0, 1, 1, K, true,  nullptr },
	{ kBypass,          "BYPASS",    9, 0, 2, 2, S, false, Names::kBypass },
};

constexpr int kNumControls = static_cast<int> (sizeof (kControls) / sizeof (kControls[0]));

inline Rect controlRect (const Control& c)
{
	return cellRect (c.section, c.col, c.row, c.span);
}

/** How many positions a selector has. */
inline int positionsOf (const Control& c)
{
	if (c.id == kBypass)
		return 2;
	return paramDef (c.id).stepCount + 1;
}

//------------------------------------------------------------------------
// Selectors - R2Synth's geometry, widened from three positions to five.
// Angles are degrees from twelve o'clock, clockwise.
//------------------------------------------------------------------------
struct Selector
{
	double cx, cy, radius, labelRadius;
	int positions;
	double angle[5];
	double nameCentreY;
};

inline Selector selectorOf (const Control& c)
{
	const Rect r = controlRect (c);
	Selector s {};
	s.radius = kSelectorDiameter / 2.0;
	s.cx = (r.left + r.right) / 2.0 + c.nudge;
	s.cy = r.top + kSelectorTopBand + s.radius;
	s.labelRadius = s.radius + 12.0;
	s.positions = positionsOf (c);
	if (s.positions < 2)
		s.positions = 2;
	if (s.positions > 5)
		s.positions = 5;
	static const double k2[] = { -45, 45 };
	static const double k3[] = { -50, 0, 50 };
	static const double k4[] = { -66, -22, 22, 66 };
	static const double k5[] = { -76, -38, 0, 38, 76 };
	const double* a = (s.positions == 2) ? k2 : (s.positions == 3) ? k3 : (s.positions == 4) ? k4 : k5;
	for (int i = 0; i < s.positions; ++i)
		s.angle[i] = a[i];
	s.nameCentreY = r.bottom - kSelectorNameH / 2.0 - 4.0;
	return s;
}

inline void selectorPoint (const Selector& s, double radius, double degrees, double& x, double& y)
{
	const double t = degrees * 3.14159265358979323846 / 180.0;
	x = s.cx + radius * std::sin (t);
	y = s.cy - radius * std::cos (t);
}

/** Where a position's name is printed: above the knob near the top,
    ending short of its mark on the left, starting past it on the right. */
inline Box selectorLabelBox (const Selector& s, int index, const std::string& text)
{
	const double t = s.angle[index];
	double px = 0.0, py = 0.0;
	selectorPoint (s, s.labelRadius, t, px, py);
	const double w = Lettering::width (text, kTextLabel);
	const double h = kTextLabel.height ();
	double left, centreY;
	if (std::fabs (t) < 10.0)
	{
		left = px - w / 2.0;
		centreY = py - 6.0;
	}
	else if (std::fabs (t) < 30.0)
	{
		// The inner pair of four: above, nudged outwards.
		left = (t < 0.0) ? px - w + 2.0 : px - 2.0;
		centreY = py - 6.0;
	}
	else if (t < 0.0)
	{
		left = px - 2.0 - w;
		centreY = py + 1.0;
	}
	else
	{
		left = px + 2.0;
		centreY = py + 1.0;
	}
	return { left, centreY - h / 2.0, left + w, centreY + h / 2.0 };
}

/** The position a click picks: -1 on the knob itself (it steps on),
    otherwise the position whose angle is nearest. */
inline int selectorPositionAt (const Selector& s, double x, double y)
{
	const double dx = x - s.cx, dy = y - s.cy;
	if (dx * dx + dy * dy <= s.radius * s.radius)
		return -1;
	const double t = std::atan2 (dx, -dy) * 180.0 / 3.14159265358979323846;
	int best = 0;
	for (int i = 1; i < s.positions; ++i)
		if (std::fabs (s.angle[i] - t) < std::fabs (s.angle[best] - t))
			best = i;
	return best;
}

//------------------------------------------------------------------------
// The screen and the header
//------------------------------------------------------------------------
/** The speaker IR's own screen and LOAD button: the SPEAKER's fourth
    column, under its TYPE selector. */
inline Rect irPanel ()
{
	const Rect a = cellRect (7, 3, 1), b = cellRect (7, 3, 2);
	return { a.left + 4, a.top + 6, a.right - 4, b.bottom - 8 };
}

/** The response screen, across the PRE-FILTER's first row. */
inline Rect responseScreen ()
{
	const Rect a = cellRect (0, 0, 0, kSectionCols[0]);
	return { a.left + 4, a.top + 2, a.right - 4, a.bottom - 10 };
}

constexpr int kWordmarkLeft = 24;

/** The preset selector in the header: ‹ name › on a small OLED. */
inline Rect presetRect ()
{
	return { kEditorWidth - kMargin - 360, 14, kEditorWidth - kMargin - 40, kHeaderHeight - 16 };
}

/** The wordmark, VOCAL PROCESSOR, as Backdrop draws it: the gap between
    the words, and the clickable box round both that opens the About box. */
constexpr double kWordmarkGap = 12.0;
inline Rect wordmarkRect ()
{
	const double right = kWordmarkLeft + Lettering::width ("VOCAL", kTextWordmark) + kWordmarkGap
	                     + Lettering::width ("PROCESSOR", kTextWordmark);
	return { kWordmarkLeft - 10, 6, static_cast<int> (right) + 8, kHeaderHeight - 6 };
}

//------------------------------------------------------------------------
// The About box - clicking the wordmark opens it over the whole panel; a
// click anywhere, or Escape, closes it. See AboutInfo.h for what is in it.
// WornVinyl's (SpaceDub's), centred on this wider panel.
//------------------------------------------------------------------------
constexpr Rect   kAboutBox       { (kEditorWidth - 620) / 2, (kEditorHeight - 400) / 2,
                                   (kEditorWidth + 620) / 2, (kEditorHeight + 400) / 2 };   // 620 x 400
constexpr double kAboutLabelX    = kAboutBox.left + 32;
constexpr double kAboutValueX    = kAboutBox.left + 182;
constexpr double kAboutValueW    = kAboutBox.right - 32 - kAboutValueX;
constexpr double kAboutWordmarkY = kAboutBox.top + 32;    // the wordmark's centre, in the box's header band
constexpr double kAboutTaglineY  = kAboutBox.top + 78;
constexpr double kAboutFirstRowY = kAboutBox.top + 118;   // the first row's centre
constexpr double kAboutRowGap    = 26;                    // row to row
constexpr double kAboutLineGap   = 17;                    // a wrapped value's lines
constexpr double kAboutFooterY   = kAboutBox.bottom - 24;
constexpr int    kAboutPathLines = 3;                     // most lines a path may take
constexpr Lettering::Style kTextAboutLabel { 6.1, Lettering::kBold };
constexpr Lettering::Style kTextAboutValue { 6.7, Lettering::kRegular };
constexpr Lettering::Style kTextAboutNote  { 5.4, Lettering::kRegular };
static_assert (kAboutBox.left >= 0 && kAboutBox.right <= kEditorWidth && kAboutBox.bottom <= kEditorHeight,
               "the About box is on the panel");

constexpr const char* kAboutTagline = "VOICE THROUGH A DEVICE";
constexpr const char* kAboutFooter  = "CLICK ANYWHERE OR PRESS ESC TO CLOSE";

/** The response screen's axes. */
constexpr double kResponseMinHz = 20.0;
constexpr double kResponseMaxHz = 20000.0;
constexpr double kResponseTopDb = 18.0;
constexpr double kResponseBottomDb = -48.0;
constexpr int kResponsePoints = 200;

//------------------------------------------------------------------------
} // namespace Layout
} // namespace VocalProcessor
